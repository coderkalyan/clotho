// $fstrobe and $fmonitor keep the descriptor they were called with. Changing the variable that held it
// neither redirects the output nor causes a display.
module top;
  int fd, fd1, fd2, a;

  task show_file(input string name);
    int rd, n;
    string line;
    rd = $fopen(name, "r");
    n = $fgets(line, rd);
    while (n != 0) begin
      $write("  %s", line);
      n = $fgets(line, rd);
    end
    $fclose(rd);
  endtask

  initial begin
    fd1 = $fopen("strobe_and_monitor_descriptor_read_at_call_1.txt", "w");
    fd2 = $fopen("strobe_and_monitor_descriptor_read_at_call_2.txt", "w");
    fd = fd1;
    $fmonitor(fd, "monitor %0d: a=%0d", $time, a);
    #10 $fstrobe(fd, "strobe %0d", $time);
    fd = fd2;
    #10 a = 1;
    #10 $fclose(fd1);
    $fclose(fd2);
    $display("file 1:");
    show_file("strobe_and_monitor_descriptor_read_at_call_1.txt");
    $display("file 2:");
    show_file("strobe_and_monitor_descriptor_read_at_call_2.txt");
    #10 $finish;
  end
endmodule
