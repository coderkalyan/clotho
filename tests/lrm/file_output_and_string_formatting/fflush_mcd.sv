// $fflush of a combined multichannel descriptor flushes each of its files.
module fflush_mcd;
  integer a, b;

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
    a = $fopen("file_output_and_string_formatting_fflush_mcd_a.txt");
    b = $fopen("file_output_and_string_formatting_fflush_mcd_b.txt");
    $fwrite(a, "in a");
    $fwrite(b, "in b");
    $fflush(a | b);
    show("file_output_and_string_formatting_fflush_mcd_a.txt");
    show("file_output_and_string_formatting_fflush_mcd_b.txt");
    $fclose(a | b);
  end
endmodule
