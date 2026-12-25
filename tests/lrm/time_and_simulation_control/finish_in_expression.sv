// $finish in a virtual method called inside an expression also stops all the
// callers of the method.
`timescale 1ns / 1ns
module top;
  class source;
    virtual function int get();
      return 1;
    endfunction
  endclass

  class ending extends source;
    virtual function int get();
      $finish;
      $display("method went on");
      return 2;
    endfunction
  endclass

  function automatic int twice(source s);
    int r;
    r = 2 * s.get();
    $display("function went on");
    return r;
  endfunction

  ending e;
  int n;
  initial begin
    e = new;
    $display("before");
    n = twice(e) + 1;
    $display("initial procedure went on");
  end
endmodule
