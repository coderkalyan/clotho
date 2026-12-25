// $fclose cancels only the $fmonitor tasks on the descriptor it closes.
module top;
  int fd1, fd2, a;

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
    fd1 = $fopen("strobe_and_monitor_fclose_keeps_other_files_1.txt", "w");
    fd2 = $fopen("strobe_and_monitor_fclose_keeps_other_files_2.txt", "w");
    $fmonitor(fd1, "a=%0d", a);
    $fmonitor(fd2, "a=%0d", a);
    a = 1;
    #10 $fclose(fd1);
    #10 a = 2;
    #10 $fclose(fd2);
    $display("file 1:");
    show_file("strobe_and_monitor_fclose_keeps_other_files_1.txt");
    $display("file 2:");
    show_file("strobe_and_monitor_fclose_keeps_other_files_2.txt");
    #10 $finish;
  end
endmodule
