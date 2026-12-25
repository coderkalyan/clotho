// $fclose cancels every $fmonitor on the channel, so a file that reuses the channel receives nothing.
module top;
  int m1, m2, a, b;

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
    m1 = $fopen("strobe_and_monitor_fclose_cancels_fmonitor_1.txt");
    $fmonitor(m1, "%0d: a=%0d", $time, a);
    a = 1;
    #10 $fmonitor(m1, "%0d: b=%0d", $time, b);
    b = 1;
    #10 a = 2;
    #10 a = 3;
    $fclose(m1);
    m2 = $fopen("strobe_and_monitor_fclose_cancels_fmonitor_2.txt");
    #10 a = 4;
    #10 b = 2;
    #10 $fclose(m2);
    $display("file 1:");
    show_file("strobe_and_monitor_fclose_cancels_fmonitor_1.txt");
    $display("file 2:");
    show_file("strobe_and_monitor_fclose_cancels_fmonitor_2.txt");
    #10 $finish;
  end
endmodule
