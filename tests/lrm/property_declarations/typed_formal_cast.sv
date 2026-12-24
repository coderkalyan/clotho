// 16.8.1 by 16.12.18: an actual is cast to the type of its formal: truncated,
// made 2-state, made signed.
module top;
  bit clk;
  logic [7:0] w, s;
  logic l;
  int t;
  bit [0:3] fail_width, fail_state, fail_sign;

  bit [0:3][7:0] ws = 32'h01020380;
  bit [0:3][7:0] ss = 32'h7f80ff00;
  logic [0:3] ls = 4'b01xz;

  property is_true(bit x);
    x;
  endproperty

  property is_zero(bit x);
    x === 1'b0;
  endproperty

  property is_negative(byte x);
    x < 0;
  endproperty

  a1: assert property (@(posedge clk) is_true(w)) else fail_width[t] = 1;
  a2: assert property (@(posedge clk) is_zero(l)) else fail_state[t] = 1;
  a3: assert property (@(posedge clk) is_negative(s)) else fail_sign[t] = 1;

  initial begin
    for (t = 0; t < 4; t++) begin
      w = ws[t];
      s = ss[t];
      l = ls[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("width fail %b", fail_width);
    $display("state fail %b", fail_state);
    $display("sign  fail %b", fail_sign);
  end
endmodule
