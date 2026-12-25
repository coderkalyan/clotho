// $fstrobe writes one line to its file, with the values at the end of the step of the call.
module top;
  int fd, a;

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
    fd = $fopen("strobe_and_monitor_fstrobe_end_of_step.txt", "w");
    a = 1;
    $fstrobe(fd, "a=%0d", a);
    a <= 2;
    #10 a = 3;
    #10 $fclose(fd);
    $display("file:");
    show_file("strobe_and_monitor_fstrobe_end_of_step.txt");
    #10 $finish;
  end
endmodule
