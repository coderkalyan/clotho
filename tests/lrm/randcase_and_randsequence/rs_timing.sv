// 18.17: code blocks execute as each production is generated, and may consume
// time (the GAP production of 18.17.7).
module top;
  initial begin
    randsequence (main)
      main : a b ;
      a    : { #5; $display("a at %0d", $time); } ;
      b    : { #3; $display("b at %0d", $time); } ;
    endsequence
    $display("next statement at %0d", $time);
  end
endmodule
