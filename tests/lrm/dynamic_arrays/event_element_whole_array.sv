// 9.4.2, 7.5.1, Table 7-1: an event control on an element responds when an operation on
// the whole array changes the value of that element, and only then.
module test;
  int d[];
  int f[2];
  initial begin
    #1;
    forever begin
      @(d[1]);
      $display("%0d: %0d", $time, d[1]);
    end
  end
  initial begin
    d = new[2];
    d[0] = 4;
    d[1] = 7;
    f[0] = 1;
    f[1] = 9;
    #2 d = new[3](d);
    #1 d = new[2];
    #1 d[0:1] = f;
    #1 d.delete();
  end
endmodule
