// $dumpfile may leave out the file name, with or without parentheses. The calls
// are not executed, because they would name dump.vcd, which another design uses.
module t;
  bit never = 0;
  initial begin
    if (never) begin
      $dumpfile;
      $dumpfile();
    end
    $display("both forms are accepted");
  end
endmodule
