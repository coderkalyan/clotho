// $fflush with no argument flushes all open files, whichever way they were opened.
module fflush_all;
  integer f, m;

  task show(string name);
    integer r, ch;
    r = $fopen(name, "r");
    $write("[");
    ch = $fgetc(r);
    while (ch != -1) begin
      $write("%c", ch[7:0]);
      ch = $fgetc(r);
    end
    $display("]");
    $fclose(r);
  endtask

  initial begin
    f = $fopen("file_output_and_string_formatting_fflush_all_f.txt", "w");
    m = $fopen("file_output_and_string_formatting_fflush_all_m.txt");
    $fwrite(f, "through fd");
    $fwrite(m, "through mcd");
    $fflush();
    show("file_output_and_string_formatting_fflush_all_f.txt");
    show("file_output_and_string_formatting_fflush_all_m.txt");
    $fclose(f);
    $fclose(m);
  end
endmodule
