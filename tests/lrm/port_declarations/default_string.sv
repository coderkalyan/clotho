// A string input port can have a default value.
module m(input var string s = "ab");
  initial begin
    #1;
    $display("%s", s);
  end
endmodule

module top;
  m u();
endmodule
