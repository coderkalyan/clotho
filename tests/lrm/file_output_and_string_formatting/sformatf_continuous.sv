// A continuous assignment from $sformatf is evaluated again when an argument changes.
module sformatf_continuous;
  int n;
  string name, s;

  assign s = $sformatf("%s=%0d", name, n);

  initial begin
    name = "a";
    n = 1;
    #1 $display("%s", s);
    n = 2;
    #1 $display("%s", s);
    name = "b";
    #1 $display("%s", s);
  end
endmodule
