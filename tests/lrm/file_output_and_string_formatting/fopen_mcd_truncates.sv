// $fopen without a type truncates a file that exists: only the types that append keep
// the contents when a file is opened for writing.
module fopen_mcd_truncates;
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
    f = $fopen("file_output_and_string_formatting_fopen_mcd_truncates.txt", "w");
    $fwrite(f, "a long first text");
    $fclose(f);
    m = $fopen("file_output_and_string_formatting_fopen_mcd_truncates.txt");
    $fwrite(m, "new");
    $fclose(m);
    show("file_output_and_string_formatting_fopen_mcd_truncates.txt");
  end
endmodule
