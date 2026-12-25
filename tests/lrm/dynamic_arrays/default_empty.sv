// 7.5: an uninitialized dynamic array has size zero; 7.5.3: delete() leaves size zero.
module test;
  int d[];
  initial begin
    $display("%0d", d.size());
    d.delete();
    $display("%0d", d.size());
  end
endmodule
