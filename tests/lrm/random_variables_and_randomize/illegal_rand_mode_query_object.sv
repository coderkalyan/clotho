class C;
  rand bit [3:0] x;
endclass

module top;
  C p = new;

  initial begin
    $display("%0d", p.rand_mode());
  end
endmodule
