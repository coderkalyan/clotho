// 18.17.4: the repeat expression gives one value, the number of times.
module top;
  int evaluated, generated;

  function int bound();
    evaluated++;
    return 3;
  endfunction

  initial begin
    randsequence (main)
      main : repeat (bound()) a ;
      a    : { generated++; } ;
    endsequence
    $display("generated: %0d", generated);
    $display("evaluated: %0d", evaluated);
  end
endmodule
