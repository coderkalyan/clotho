// Ruling on 11.4.13 with 11.4.4: value and low, value and high, and low and high are compared
// separately, each pair by its own signs; next to $ only the other bound is compared (6.20.7).
module top;
  logic signed [7:0] s;
  initial begin
    s = -1;
    $display("signed low, unsigned high %b", s inside {[0:8'd255]});
    $display("unsigned low, $ %b", s inside {[8'd5:$]});
    $display("empty: unsigned 5 to signed 3 %b", s inside {[8'd5:3]});
    s = 5;
    $display("empty: -5 is above unsigned 10 %b", s inside {[-5:8'd10]});
  end
endmodule
