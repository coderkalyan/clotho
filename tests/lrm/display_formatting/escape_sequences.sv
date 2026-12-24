// Backslash escapes print their character; %% prints one percent sign and
// takes no argument.
module top;
  initial begin
    $display("\\\t\\\n\"%%\123");
    $display("%%%0d%%", 5);
  end
endmodule
