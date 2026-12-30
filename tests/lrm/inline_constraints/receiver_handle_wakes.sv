// @* runs again when the handle that randomize() is called on changes, with or without a
// block (9.4.2.2, 18.7).
module t;
  class C;
    rand bit [7:0] x;
  endclass

  C c, a, b;
  int plain, inlined;

  always @* begin
    void'(c.randomize());
    plain++;
  end

  always @* begin
    void'(c.randomize() with { x == 3; });
    inlined++;
  end

  initial begin
    a = new;
    b = new;
    #1 c = a;
    #1 c = b;
    #1 $display("%0d %0d %0d", plain, inlined, b.x);
  end
endmodule
