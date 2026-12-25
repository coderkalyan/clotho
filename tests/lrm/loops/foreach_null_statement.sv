// 12.7, Syntax 12-5: unlike the other loops, foreach takes no null statement.
module t;
  int a [2];

  initial begin
    foreach (a[k]) ;
    $display("foreach");
  end
endmodule
