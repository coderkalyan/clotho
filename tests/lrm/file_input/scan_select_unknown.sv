// 21.3.4.3, 6.11.2: a z digit read into a part-select stays z in a 4-state vector and
// becomes 0 in a 2-state one.
module top;
  integer code;
  logic [15:0] four;
  bit [15:0] two;
  initial begin
    four = 16'ha5a5;
    code = $sscanf("1z", "%h", four[7:0]);
    $display("4-state %0d %b", code, four);
    two = 16'ha5a5;
    code = $sscanf("1z", "%h", two[11:4]);
    $display("2-state %0d %b", code, two);
  end
endmodule
