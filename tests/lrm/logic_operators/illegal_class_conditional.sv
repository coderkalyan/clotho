module t;
  class B;
  endclass
  class D extends B;
  endclass
  class U;
  endclass
  B b;
  D d, d2;
  U u;
  logic one = 1'b1;
  initial begin
    $display("%b", (one ? b : u) == null);
  end
endmodule
