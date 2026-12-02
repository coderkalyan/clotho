// $sformatf / $sformat / string concatenation in a hot loop. Iteration i (one transaction;
// `tick` is flipped, then #1, so iteration i runs at time i ns) builds
//   s1 = $sformatf("%0d:%h:%s:%0t", i, v, name, $time)
//   s2 = $sformatf("[%d|%0h|%0d]", v, v >> 3, -i)       (%d of a 32-bit unsigned: width 10)
//   $sformat(s3, "%s/%0d", name, i)
//   s4 = {s1, "|", s2, "|", s3}
// with v = i * 2654435761 (32 bit) and name cycling over four strings. $timeformat(-9, 0,
// "ns", 0) fixes %0t to the integer number of ns plus the suffix. Every iteration adds the
// four lengths to `lens`; on every 7th iteration the bytes of s4 go into a 31-multiplier
// checksum. Expected value: ref.py (formats re-implemented from LRM 21.2.1.x / 21.3.3).
`timescale 1ns / 1ps

`ifndef SF_ITERS
`define SF_ITERS 5000000
`endif

module tb_sformatf;
  localparam int N = `SF_ITERS;

  reg tick = 1'b0;
  longint lens = 0;
  bit [31:0] cs = 32'd0;

`ifdef BENCH_MARKS
  bench_marker #(.ANY_CHANGE(1)) bench_marker_i (.clk(tick));
`endif

  function automatic string nm(int k);
    case (k & 3)
      0: return "alpha";
      1: return "be";
      2: return "gamma_x";
      default: return "d";
    endcase
  endfunction

  initial begin
    $timeformat(-9, 0, "ns", 0);
    for (int i = 0; i < N; i++) begin
      bit [31:0] v;
      int neg;
      string name, s1, s2, s3, s4;
      v = 32'(i) * 32'd2654435761;
      neg = -i;
      name = nm(i);
      s1 = $sformatf("%0d:%h:%s:%0t", i, v, name, $time);
      s2 = $sformatf("[%d|%0h|%0d]", v, v >> 3, neg);
      $sformat(s3, "%s/%0d", name, i);
      s4 = {s1, "|", s2, "|", s3};
      lens += s1.len() + s2.len() + s3.len() + s4.len();
      if (i % 7 == 0) begin
        for (int j = 0; j < s4.len(); j++) cs = cs * 32'd31 + 32'(s4.getc(j));
      end
      tick = ~tick;
      #1;
    end
    $display("m_sformatf done iters=%0d lens=%0d cs=%h", N, lens, cs);
    $finish;
  end
endmodule
