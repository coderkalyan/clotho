// 8.19: an instance constant is assigned once per construction. Several assignments
// are legal if only one is executed, and one in a loop if the loop runs once.
module t;
  class Branch;
    const int size;
    function new(bit big);
      if (big) size = 8;
      else size = 4;
    endfunction
  endclass

  class Early;
    const int mode;
    function new(bit fast);
      if (fast) begin
        mode = 1;
        return;
      end
      mode = 2;
    endfunction
  endclass

  class Loop;
    const int count;
    function new(int n);
      repeat (n) count = 7;
    endfunction
  endclass

  initial begin
    Branch b;
    Early e;
    Loop l;
    b = new(1'b1);
    $display("if %0d", b.size);
    b = new(1'b0);
    $display("else %0d", b.size);
    e = new(1'b1);
    $display("before return %0d", e.mode);
    e = new(1'b0);
    $display("without return %0d", e.mode);
    l = new(1);
    $display("loop %0d", l.count);
  end
endmodule
