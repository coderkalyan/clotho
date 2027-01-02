// 6.5, 10.6.2: a force or release is legal on a variable whose assignments are all of one
// kind, however many bits, ports and subroutines make them. A force is itself neither a
// continuous nor a procedural assignment.
module child(output logic o, input logic i, ref logic [1:0] r);
  assign o = i;
  initial #1 force r = 2'b11;
endmodule

module top;
  logic a = 1'b1;
  logic [1:0] continuous;
  logic [1:0] procedural;
  logic [1:0] shared;
  assign continuous[0] = a;
  child u(.o(continuous[1]), .i(a), .r(shared));

  task write_high();
    procedural[1] = 1'b1;
  endtask

  initial begin
    procedural[0] = 1'b0;
    write_high();
    shared[0] = 1'b0;
    shared[1] = 1'b0;
    force continuous = 2'b00;
    force procedural = 2'b01;
    #2 $display("forced %b %b %b", continuous, procedural, shared);
    release continuous;
    release {procedural, shared};
    #1 $display("released %b %b %b", continuous, procedural, shared);
  end
endmodule
