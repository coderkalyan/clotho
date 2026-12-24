module top;
  int d[];
  task automatic hold(ref int r);
    d = new[3](d);
    r = r + 10;
    $display("reference %0d", r);
  endtask
  initial begin
    d = new[2];
    d[1] = 2;
    hold(d[1]);
    $display("array %0d size %0d", d[1], d.size());
  end
endmodule
