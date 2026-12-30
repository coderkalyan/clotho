// A caller's variable wider than 64 bits is compared whole (18.3, 18.7).
module t;
  class C;
    rand bit [99:0] w;
  endclass
  C c;
  bit [99:0] wide = 100'h8_0000_0000_0000_0000_0000_0001;
  int ret;
  initial begin
    c = new;
    ret = c.randomize() with { w == wide; };
    $display("%0d %h", ret, c.w);
  end
endmodule
