// 18.17.1: weights are evaluated when their production is selected, each once
// per selection.
module top;
  int evaluated[2];
  int generated;

  function int weight(int i);
    evaluated[i]++;
    return i + 1;
  endfunction

  initial begin
    randsequence (main)
      main : repeat (20) pick ;
      pick : a := (weight(0)) | a := (weight(1)) ;
      a    : { generated++; } ;
    endsequence
    $display("selections: %0d", generated);
    $display("evaluations: %0d %0d", evaluated[0], evaluated[1]);
  end
endmodule
