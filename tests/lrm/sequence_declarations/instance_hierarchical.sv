// 16.8: an instance may use a hierarchical name; its body belongs to that module instance.
module sub #(parameter N = 1);
  bit b;
  sequence s(x);
    x ##N b;
  endsequence
endmodule

module top;
  bit clk;
  bit a, b;
  int n;
  bit [1:3] u1_hit, u2_hit;

  sub #(.N(1)) u1();
  sub #(.N(2)) u2();

  cover property (@(posedge clk) u1.s(a)) u1_hit[n] = 1;
  cover property (@(posedge clk) u2.s(a)) u2_hit[n] = 1;

  // top.b stays 0.
  initial begin
    for (n = 1; n <= 3; n++) begin
      a = (n == 1);
      u1.b = (n == 2);
      u2.b = (n == 3);
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("u1.s: %b", u1_hit);
    $display("u2.s: %b", u2_hit);
  end
endmodule
