// 10.6.1, 10.6.2, 13.5.2: a write through a ref argument to a forced or assigned variable
// is overridden, and lands again afterwards.
module top;
  logic [7:0] rf;

  task automatic put(ref logic [7:0] r);
    r = 8'h3c;
  endtask

  initial begin
    force rf = 8'ha5;
    #1 put(rf);
    #1 $display("forced: %h", rf);
    release rf;
    #1 put(rf);
    #1 $display("released: %h", rf);
    assign rf = 8'ha5;
    #1 put(rf);
    #1 $display("assigned: %h", rf);
    deassign rf;
    #1 put(rf);
    #1 $display("deassigned: %h", rf);
  end
endmodule
