// 26.2: a covergroup declared in a package is a type usable through ::.
package p;
  covergroup seen with function sample(bit b);
    coverpoint b;
  endgroup
endpackage

module top;
  p::seen s = new;
  initial begin
    s.sample(1'b0);
    $display("one value %0.0f", s.get_coverage());
    s.sample(1'b1);
    $display("both values %0.0f", s.get_coverage());
  end
endmodule
