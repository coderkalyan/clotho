// %% in a format known only at run time takes no argument, so one argument is enough
// for this format and there is nothing to warn about.
module runtime_no_argument_specifiers;
  string fmt, s;

  initial begin
    fmt = "5%% %0d";
    $sformat(s, fmt, 7);
    $display("[%s]", s);
    s = $sformatf(fmt, 8);
    $display("[%s]", s);
  end
endmodule
