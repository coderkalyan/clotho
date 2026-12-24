// 18.17: production names are local to their randsequence. Another one can use
// them again, and so can a variable outside.
module top;
  int item;

  initial begin
    item = 9;
    randsequence (main)
      main : item ;
      item : { $display("first item"); } ;
    endsequence
    randsequence (main)
      main : item ;
      item : { $display("second item"); } ;
    endsequence
    $display("item=%0d", item);
  end
endmodule
