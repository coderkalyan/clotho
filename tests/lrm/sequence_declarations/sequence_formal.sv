// 16.8.1: a formal argument of type sequence stands for a sequence expression.
module top;
  bit clk;
  bit a, b, c;
  int n;
  bit [1:6] ta = 6'b101010;
  bit [1:6] tb = 6'b010100;
  bit [1:6] tc = 6'b001000;
  bit [1:6] followed_hit, repeated_hit;

  sequence followed(sequence x);
    x ##1 c;
  endsequence

  // The reference is replaced by (a ##1 b), which may be repeated.
  sequence repeated(sequence x);
    x[*2];
  endsequence

  cover property (@(posedge clk) followed(a ##1 b)) followed_hit[n] = 1;
  cover property (@(posedge clk) repeated(a ##1 b)) repeated_hit[n] = 1;

  initial begin
    for (n = 1; n <= 6; n++) begin
      a = ta[n];
      b = tb[n];
      c = tc[n];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("concatenated: %b", followed_hit);
    $display("repeated:     %b", repeated_hit);
  end
endmodule
