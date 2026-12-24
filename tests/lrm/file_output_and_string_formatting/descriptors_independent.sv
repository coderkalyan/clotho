// Two file descriptors and a multichannel descriptor are open together. Each write
// reaches its own file, and closing one leaves the others open.
module descriptors_independent;
  integer f1, f2, m;

  task show(string label, string name);
    integer r, ch;
    r = $fopen(name, "r");
    $write("%s [", label);
    ch = $fgetc(r);
    while (ch != -1) begin
      $write("%c", ch[7:0]);
      ch = $fgetc(r);
    end
    $display("]");
    $fclose(r);
  endtask

  initial begin
    f1 = $fopen("file_output_and_string_formatting_descriptors_independent_1.txt", "w");
    m = $fopen("file_output_and_string_formatting_descriptors_independent_m.txt");
    f2 = $fopen("file_output_and_string_formatting_descriptors_independent_2.txt", "w");
    $fdisplay(f1, "f1 all open");
    $fdisplay(m, "m all open");
    $fdisplay(f2, "f2 all open");
    $fclose(m);
    $fdisplay(f1, "f1 after closing m");
    $fclose(f1);
    $fdisplay(f2, "f2 after closing f1");
    $fclose(f2);
    show("f1", "file_output_and_string_formatting_descriptors_independent_1.txt");
    show("m", "file_output_and_string_formatting_descriptors_independent_m.txt");
    show("f2", "file_output_and_string_formatting_descriptors_independent_2.txt");
  end
endmodule
