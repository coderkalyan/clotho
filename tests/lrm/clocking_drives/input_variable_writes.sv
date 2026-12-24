// 14.16.2: only a variable associated with an output clockvar may not be written
// by assign or force; one that is just a clocking input may.
module t;
  bit clk;
  logic a, f;
  clocking cb @(posedge clk);
    input a, f;
  endclocking
  assign a = 1;
  initial force f = 1;
  initial #5 clk = 1;
  initial begin
    @(cb);
    $display("a=%b f=%b", cb.a, cb.f);
  end
endmodule
