// 18.17.2: if selects a production; a code block cannot stand in its place.
module top;
  initial
    randsequence ()
      main : if (1) { $display("block"); } ;
    endsequence
endmodule
