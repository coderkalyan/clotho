// 10.10, 10.10.2: each integral item is assigned to one element, extended or truncated; the bits are not joined.
module top;
  byte BA [2];
  initial begin
    BA = {4'h6, 4'hF};
    $display("narrow %h %h", BA[0], BA[1]);
    BA = {16'h1234, 8'h56};
    $display("wide %h %h", BA[0], BA[1]);
  end
endmodule
