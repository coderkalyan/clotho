// 23.3.3.5, 7.6: an array port can be connected to an element of a larger array
// and takes that row alone, also where one side is a net and the other a
// variable.
module net_ports(input wire [7:0] i[0:1], output wire [7:0] o[0:1]);
  assign o[0] = i[0] + 8'h01;
  assign o[1] = i[1] + 8'h02;
endmodule

module var_ports(input var logic [7:0] i[0:1], output logic [7:0] o[0:1]);
  assign o[0] = i[0] + 8'h01;
  assign o[1] = i[1] + 8'h02;
endmodule

module top;
  logic [7:0] big[0:3][0:1];
  logic [7:0] vars[0:3][0:1];
  wire [7:0] nets[0:3][0:1];
  net_ports a(big[0], vars[0]);
  var_ports b(big[2], nets[2]);

  initial begin
    big[0][0] = 8'h10;
    big[0][1] = 8'h20;
    big[2][0] = 8'h30;
    big[2][1] = 8'h40;
    #1 $display("net ports, variable row %h %h", vars[0][0], vars[0][1]);
    $display("variable ports, net row %h %h", nets[2][0], nets[2][1]);
    $display("other variable row %h %h", vars[1][0], vars[1][1]);
    $display("other net row %h %h", nets[1][0], nets[1][1]);
  end
endmodule
