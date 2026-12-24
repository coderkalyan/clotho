// A format known only at run time is interpreted also when no argument follows it: %% is
// one percent sign. An empty format gives the empty string.
module runtime_no_arguments;
  string fmt, s;

  initial begin
    s = "old";
    fmt = "";
    $sformat(s, fmt);
    $display("empty [%s]", s);
    fmt = "plain";
    $sformat(s, fmt);
    $display("text [%s]", s);
    fmt = "a%%b";
    $sformat(s, fmt);
    $display("percent [%s]", s);
    s = $sformatf(fmt);
    $display("function [%s]", s);
  end
endmodule
