// $fclose in the same step cancels a pending $fstrobe, so neither the file nor its successor gets it.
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
    a = 1;
    fd1 = $fopen("strobe_and_monitor_fclose_cancels_fstrobe_1.txt", "w");
    $fstrobe(fd1, "a=%0d", a);
    $fclose(fd1);
    fd2 = $fopen("strobe_and_monitor_fclose_cancels_fstrobe_2.txt", "w");
    #10 $fclose(fd2);
    $display("file 1:");
    show_file("strobe_and_monitor_fclose_cancels_fstrobe_1.txt");
    $display("file 2:");
    show_file("strobe_and_monitor_fclose_cancels_fstrobe_2.txt");
    #10 $finish;
  end
endmodule
