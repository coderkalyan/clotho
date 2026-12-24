// 23.3.3.2, 23.3.3.3, 11.4.12: an output port can drive a concatenation of
// variables, each of which takes as many bits as it has, whether the port
// itself is a variable or a net.
module variable_port(output logic [11:0] o);
  assign o = 12'habc;
endmodule

module net_port(output wire [11:0] o);
  assign o = 12'habc;
endmodule

module t;
  logic [3:0] hi, hi2;
  logic [7:0] lo, lo2;
  variable_port narrow_first(.o({hi, lo}));
  net_port      wide_first(.o({lo2, hi2}));
  initial begin
    #1 $display("variable port, narrow first %h %h", hi, lo);
    $display("net port, wide first %h %h", lo2, hi2);
  end
endmodule
