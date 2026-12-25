// $timeformat also governs %t in string formatting and file output.
`timescale 1ns / 100ps
module top;
  string text;
  int fd;
  initial begin
    $timeformat(-12, 0, " ps", 0);
    #2.5;
    text = $sformatf("%t", $realtime);
    $display("string %s", text);
    fd = $fopen("time_and_simulation_control_timeformat_other_outputs.txt", "w");
    $fdisplay(fd, "%t", $realtime);
    $fclose(fd);
    fd = $fopen("time_and_simulation_control_timeformat_other_outputs.txt", "r");
    void'($fgets(text, fd));
    $fclose(fd);
    $write("file %s", text);
  end
endmodule
