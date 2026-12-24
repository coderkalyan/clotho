// 8.16, 6.24.2: between classes that are not cast compatible $cast compiles and
// returns 0, even when the source handle is null.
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
    Left l;
    Right r;
    int ok;

    l = new;
    r = new;
    ok = $cast(l, r);
    $display("object: %0d tag %0d", ok, l.tag);

    r = null;
    ok = $cast(l, r);
    $display("null: %0d unchanged %0d", ok, l != null);
  end
endmodule
