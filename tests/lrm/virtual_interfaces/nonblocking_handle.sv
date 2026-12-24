// The handle itself can be the target of a nonblocking assignment.
interface bus;
  int x = 0;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;

  initial begin
    v = a;
    v <= b;
    $display("before %b %b", v == a, v == b);
    #1 $display("after %b %b", v == a, v == b);
  end
endmodule
