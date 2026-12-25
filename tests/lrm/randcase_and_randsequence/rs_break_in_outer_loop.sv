// 18.17.6: break in a code block jumps out of the randsequence block. A loop
// around that goes on.
module top;
  initial begin
    for (int pass = 0; pass < 2; pass++) begin
      randsequence (main)
        main : a b ;
        a    : { $display("pass %0d: a", pass); break; } ;
        b    : { $display("pass %0d: b", pass); } ;
      endsequence
      $display("pass %0d: next statement", pass);
    end
    $display("after the loop");
  end
endmodule
