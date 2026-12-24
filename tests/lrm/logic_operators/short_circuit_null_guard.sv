// 11.3.5: the run-time error of a skipped operand, here a null dereference, does
// not occur.
module t;
  class C;
    int x = 3;
  endclass
  C h;
  logic r;
  int v;
  task show();
    r = h != null && h.x == 3;
    $display("&&: %b", r);
    r = h == null || h.x == 3;
    $display("||: %b", r);
    r = (h != null) -> (h.x == 3);
    $display("->: %b", r);
    v = h == null ? -1 : h.x;
    $display("?:: %0d", v);
  endtask
  initial begin
    $display("null");
    show();
    h = new;
    $display("object");
    show();
  end
endmodule
