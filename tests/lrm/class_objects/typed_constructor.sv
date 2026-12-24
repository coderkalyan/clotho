// 8.8: a typed constructor call constructs the named type, with the arguments
// of its constructor, whatever the type of the target.
class C;
  int x = 1;
  virtual function string kind();
    return "C";
  endfunction
endclass

class D extends C;
  int y = 2;
  int v;
  function new(int v);
    this.v = v;
  endfunction
  virtual function string kind();
    return "D";
  endfunction
endclass

module top;
  C declared = D::new(4);
  C c;
  C arr[2];
  D d;
  initial begin
    $display("declaration kind %s", declared.kind());
    c = D::new(.v(5));
    $display("kind %s", c.kind());
    if ($cast(d, c)) $display("x %0d, y %0d, v %0d", d.x, d.y, d.v);
    arr[1] = D::new(6);
    $display("element kind %s", arr[1].kind());
  end
endmodule
