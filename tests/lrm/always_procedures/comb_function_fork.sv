// 13.4.4: a function called from an always procedure may contain fork-join_none.
// The call does not block, so always_comb may make it (9.2.2.2.2). Every run of
// the always_comb calls the function and starts a child.
module top;
  int a, y;

  function int bump(int x);
    fork
      #1 $display("child at %0d", $time);
    join_none
    return x + 1;
  endfunction

  always_comb y = bump(a);

  initial begin
    #2 a = 1;
    #2 $display("y=%0d", y);
  end
endmodule
