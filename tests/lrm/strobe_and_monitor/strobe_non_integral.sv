// Real, string and unpacked array arguments are read at the end of the step, as integral ones are.
module top;
  real r;
  string s;
  byte msg [0:2];

  initial begin
    r = 1.25;
    s = "old";
    msg[0] = "c";
    msg[1] = "a";
    msg[2] = "t";
    $strobe("real=%0.2f string=%s array=%s", r, s, msg);
    r = 2.5;
    s = "new";
    msg[0] = "b";
    #10 $finish;
  end
endmodule
