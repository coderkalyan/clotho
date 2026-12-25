// 6.7.1, 7.2.1: a net can be a packed structure, driven by member and read as
// a vector. The declaration is the example of 6.7.1.
module t;
  wire struct packed {
    logic       ecc;
    logic [7:0] data;
  } memsig;
  logic [7:0] d;

  assign memsig.data = d;
  assign memsig.ecc = ^memsig.data;

  initial begin
    d = 8'h07;
    #1 $display("%b", memsig);
    d = 8'h81;
    #1 $display("%b", memsig);
  end
endmodule
