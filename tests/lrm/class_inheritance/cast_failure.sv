// 8.16, 6.24.2: $cast returns 0 and leaves the destination alone when the object is
// not of the destination class.
module t;
  class Base;
  endclass

  class Left extends Base;
    int tag = 7;
  endclass

  class Right extends Base;
    int tag = 8;
  endclass

  initial begin
    Base b;
    Left l;
    Right r;
    int ok;

    l = new;
    b = new;
    ok = $cast(l, b);
    $display("base object: %0d tag %0d", ok, l.tag);

    r = new;
    b = r;
    ok = $cast(l, b);
    $display("sibling object: %0d tag %0d", ok, l.tag);
  end
endmodule
