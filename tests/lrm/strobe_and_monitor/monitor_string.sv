// A string argument is compared by its contents, with a copy that a write to one character cannot reach.
module top;
  string s, t;

  initial begin
    $monitor("%0d: %s", $time, s);
    t = "tw";
    s = "one";
    #10 s = "two";
    #10 s = {t, "o"};
    #10 s[0] = "T";
    #10 $finish;
  end
endmodule
