// A begin-end block may hold no statement, or only null statements.
module m;
  initial begin
    begin end
    begin : named end : named
    begin ; ; end
    $display("%0d: after", $time);
  end
endmodule
