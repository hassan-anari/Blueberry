//! seg_tract MODEL.onnx FRAMES.rgb W H N MODE(mp|modnet) OUT_MASKS.raw [threads]
//! FRAMES.rgb: N frames of W x H RGB24 already resized to the model input size (by the caller).
//! mp: input pixel_values [1,3,H,W] in [0,1]; modnet: input [1,3,H,W] normalised to [-1,1]. Output: N x (H*W) u8 masks.
//! Prints JSON with load/first/warm timings so the harness can compare against onnxruntime (dev-time reference).
use std::io::{Read, Write};
use std::time::Instant;
use tract_onnx::prelude::*;

fn main() -> TractResult<()> {
    let a: Vec<String> = std::env::args().collect();
    let (model, frames, w, h, n, mode, out) = (&a[1], &a[2], a[3].parse::<usize>()?, a[4].parse::<usize>()?, a[5].parse::<usize>()?, a[6].as_str(), &a[7]);
    let threads: usize = a.get(8).map(|s| s.parse().unwrap_or(1)).unwrap_or(1);
    let ex = if threads > 1 { tract_linalg::multithread::Executor::multithread(threads) } else { tract_linalg::multithread::Executor::SingleThread };
    tract_linalg::multithread::set_default_executor(ex);
    let t0 = Instant::now();
    let plan = tract_onnx::onnx().model_for_path(model)?
        .with_input_fact(0, f32::fact([1, 3, h, w]).into())?
        .into_optimized()?.into_runnable()?;
    let load_ms = t0.elapsed().as_secs_f64() * 1000.0;
    let mut buf = Vec::new(); std::fs::File::open(frames)?.read_to_end(&mut buf)?;
    let mut of = std::fs::File::create(out)?;
    let mut times = Vec::new();
    for f in 0..n {
        let px = &buf[f * w * h * 3..(f + 1) * w * h * 3];
        let t = tract_ndarray::Array4::from_shape_fn((1, 3, h, w), |(_, c, y, x)| {
            let v = px[(y * w + x) * 3 + c] as f32 / 255.0;
            if mode == "modnet" { (v - 0.5) / 0.5 } else { v }
        });
        let s = Instant::now();
        let r = plan.run(tvec!(t.into_tensor().into()))?;
        times.push(s.elapsed().as_secs_f64() * 1000.0);
        let o = r[0].to_plain_array_view::<f32>()?;
        let m: Vec<u8> = o.iter().map(|v| (v.clamp(0.0, 1.0) * 255.0).round() as u8).collect();
        of.write_all(&m)?;
    }
    let first = times[0];
    let mut warm: Vec<f64> = times[1..].to_vec(); warm.sort_by(|a, b| a.partial_cmp(b).unwrap());
    let med = if warm.is_empty() { first } else { warm[warm.len() / 2] };
    println!("{{\"model\":\"{}\",\"w\":{},\"h\":{},\"frames\":{},\"threads\":{},\"load_ms\":{:.1},\"first_ms\":{:.2},\"warm_median_ms\":{:.2},\"fps\":{:.1}}}",
             model, w, h, n, threads, load_ms, first, med, 1000.0 / med);
    Ok(())
}
