// atohex(), atooct() and atobin() accept underscores and the digits of their
// base, and stop at anything else.
module t;
  string s;
  initial begin
    s = "1F";
    $display("hex upper case %0d", s.atohex());
    s = "beef";
    $display("hex lower case %0d", s.atohex());
    s = "1_0";
    $display("hex underscore %0d", s.atohex());
    s = "aG1";
    $display("hex stop %0d", s.atohex());
    s = "'h1F";
    $display("hex prefix %0d", s.atohex());
    s = "7_7";
    $display("oct underscore %0d", s.atooct());
    s = "1781";
    $display("oct stop %0d", s.atooct());
    s = "1_1";
    $display("bin underscore %0d", s.atobin());
    s = "1021";
    $display("bin stop %0d", s.atobin());
  end
endmodule
