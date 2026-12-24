// 18.17.3: the item that matches is generated, expressions separated by commas
// share a production, and default takes the rest. An item after one with
// several expressions still has its own production.
module top;
  initial
    for (int device = 8; device < 13; device++) begin
      $write("%0d: ", device);
      randsequence ()
        select  : case (device & 7)
            0       : network ;
            1, 2    : disk ;
            3       : tape ;
            default : memory ;
          endcase ;
        network : { $display("network"); } ;
        disk    : { $display("disk"); } ;
        tape    : { $display("tape"); } ;
        memory  : { $display("memory"); } ;
      endsequence
    end
endmodule
