// 6.18: the definition of a type declared forward as a class can be a typedef of a
// class specialization.
module t;
  typedef class Vfour;

  class H;
    Vfour v;
  endclass

  class Vec #(int size = 1);
    bit [size-1:0] a;
  endclass

  typedef Vec#(4) Vfour;

  H h = new;
  initial begin
    h.v = new;
    $display("%0d", $bits(h.v.a));
  end
endmodule
