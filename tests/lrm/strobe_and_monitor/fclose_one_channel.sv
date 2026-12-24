// $fstrobe and $fmonitor write to every channel of a combined descriptor. Closing one channel stops the
// output to that channel only, and a file that reuses the channel receives nothing.
module top;
  int m1, m2, m3, a;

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
    m1 = $fopen("strobe_and_monitor_fclose_one_channel_1.txt");
    m2 = $fopen("strobe_and_monitor_fclose_one_channel_2.txt");
    $fmonitor(m1 | m2, "monitor %0d: a=%0d", $time, a);
    #10 $fstrobe(m1 | m2, "strobe %0d", $time);
    #10 $fstrobe(m1 | m2, "strobe %0d", $time);
    $fclose(m1);
    m3 = $fopen("strobe_and_monitor_fclose_one_channel_3.txt");
    #10 a = 1;
    #10 $fclose(m2);
    $fclose(m3);
    $display("file 1:");
    show_file("strobe_and_monitor_fclose_one_channel_1.txt");
    $display("file 2:");
    show_file("strobe_and_monitor_fclose_one_channel_2.txt");
    $display("file 3:");
    show_file("strobe_and_monitor_fclose_one_channel_3.txt");
    #10 $finish;
  end
endmodule
