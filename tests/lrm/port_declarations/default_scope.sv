// A default port value is evaluated in the scope of the module that has the port.
// The instantiating module's parameter of the same name counts only when written.
parameter logic [7:0] My_DataIn = 8'hff;

module bus_conn(output logic [7:0] dataout, input [7:0] datain = My_DataIn);
  assign dataout = datain;
endmodule

module bus_connect1(output logic [31:0] dataout, input [7:0] datain);
  parameter logic [7:0] My_DataIn = 8'h00;
  bus_conn bconn0(dataout[31:24], 8'h0f);
  bus_conn bconn1(dataout[23:16]);
  bus_conn bconn2(dataout[15:8], My_DataIn);
  bus_conn bconn3(dataout[7:0]);
endmodule

module top;
  wire [31:0] w;
  bus_connect1 u(w, 8'h55);
  initial begin
    #1;
    $display("%h", w);
  end
endmodule
