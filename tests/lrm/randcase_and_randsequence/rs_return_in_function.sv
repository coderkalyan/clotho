// 18.17.6: return in a code block belongs to the production, not to the
// function around the randsequence, so it needs no value and does not leave
// the function.
module top;
  function int f();
    randsequence (main)
      main : a b ;
      a    : { return; } tail ;
      tail : { $display("tail"); } ;
      b    : { $display("b"); } ;
    endsequence
    $display("after the block");
    return 5;
  endfunction

  initial
    $display("f returns %0d", f());
endmodule
