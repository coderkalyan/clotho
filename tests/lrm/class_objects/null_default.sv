// 8.4, 8.12: declaring a class variable creates no object; it holds null.
class C;
  int x;
endclass

module top;
  C p;
  C arr[2];

  function automatic void local_variable();
    C a;
    $display("automatic %0d", a == null);
    a = new;
  endfunction

  initial begin
    $display("static %0d", p == null);
    $display("element %0d", arr[1] == null);
    local_variable();
    local_variable();
    p = new;
    $display("after new %0d", p == null);
    p = null;
    $display("after null %0d", p == null);
  end
endmodule
