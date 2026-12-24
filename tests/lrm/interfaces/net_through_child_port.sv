// 6.5, 6.6.5, Table 23-1: child inout ports drive and read a pulled-up interface net.
interface i2c;
  tri1 sda;
endinterface

module pad(inout wire io, input logic low);
  logic in;
  assign io = low ? 1'b0 : 1'bz;
  assign in = io;
endmodule

module dev(i2c p, input logic low);
  pad g(.io(p.sda), .low(low));
endmodule

module top;
  logic [2:0] low;
  i2c b0();
  i2c b1();
  dev d0(.p(b0), .low(low[0]));
  dev d1(.p(b0), .low(low[1]));
  dev d2(.p(b1), .low(low[2]));
  task show(input string who);
    $display("%s low: b0=%b b1=%b d1 reads %b", who, b0.sda, b1.sda, d1.g.in);
  endtask
  initial begin
    low = 3'b000;
    #1 show("none");
    low = 3'b001;
    #1 show("d0");
    low = 3'b010;
    #1 show("d1");
    low = 3'b100;
    #1 show("d2");
  end
endmodule
