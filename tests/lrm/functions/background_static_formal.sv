// 13.4.2, 13.4.4: the processes spawned by a static function share its formals:
// both see the argument of the last call.
module top;
  function void f(int n);
    fork
      #1 $display("%0d", n);
    join_none
  endfunction

  initial begin
    f(1);
    f(2);
  end
endmodule
