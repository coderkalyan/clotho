class C;
  rand bit [3:0] a [2];
endclass

module top;
  C p = new;

  initial begin
    $display("%0d", p.a.rand_mode());
  end
endmodule
