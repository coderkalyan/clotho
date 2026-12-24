// 20.11, Table 20-8, 39.4.1: without arguments, the task controls the whole assertion system,
// including assertions that are in no instance.
package p;
  function void check(bit v);
    a1: assert (v) $display("package function");
  endfunction

  class C;
    function void check(bit v);
      a1: assert (v) $display("class method");
    endfunction
  endclass
endpackage

module top;
  p::C obj;

  initial begin
    obj = new;
    $assertoff;
    p::check(1);
    obj.check(1);
    $asserton;
    $display("on");
    p::check(1);
    obj.check(1);
  end
endmodule
