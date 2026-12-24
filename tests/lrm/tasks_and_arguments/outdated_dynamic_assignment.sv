module top;
  int d[];
  int other[];
  task automatic hold(ref int r);
    d = other;
    r = r + 10;
    $display("reference %0d", r);
  endtask
  initial begin
    d = new[2];
    d[1] = 2;
    other = new[2];
    other[1] = 6;
    hold(d[1]);
    $display("array %0d", d[1]);
  end
endmodule
