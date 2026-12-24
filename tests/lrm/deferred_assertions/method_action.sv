// 16.4, 13.4.1: the subroutine can be a void function method, a task method, or a nonvoid
// function cast to void.
module top;
  class Reporter;
    int id;
    function new(int i);
      id = i;
    endfunction
    function void success(int v);
      $display("reporter %0d: success %0d", id, v);
    endfunction
    task failure(int v);
      $display("reporter %0d: failure %0d", id, v);
    endtask
  endclass
  Reporter r = new(7);
  function automatic int code(int v);
    $display("cast function: %0d", v);
    return v;
  endfunction
  initial begin
    #1;
    a1: assert #0 (1) r.success(1); else r.failure(1);
    #1;
    a2: assert #0 (0) r.success(2); else r.failure(2);
    #1;
    a3: assert #0 (0) else void'(code(3));
    #1 $finish;
  end
endmodule
