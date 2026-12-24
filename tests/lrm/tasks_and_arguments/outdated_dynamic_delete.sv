module top;
  int d[];
  task automatic hold(ref int r);
    d.delete();
    r = r + 10;
    $display("reference %0d", r);
  endtask
  initial begin
    d = new[2];
    d[1] = 2;
    hold(d[1]);
    $display("size %0d", d.size());
  end
endmodule
