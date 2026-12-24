// 5.7.1: neither a sized nor an unsized decimal is limited to 64 bits. The value
// is 2**64 + 5.
module t;
  logic [71:0] v;
  initial begin
    v = 72'd18446744073709551621;
    $display("sized %h", v);
    v = 18446744073709551621;
    $display("unsized %h", v);
  end
endmodule
