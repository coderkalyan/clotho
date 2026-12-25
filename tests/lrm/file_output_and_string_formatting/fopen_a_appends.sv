// Type "a" creates a file that does not exist and writes at the end of one that does.
module fopen_a_appends;
  integer f;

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
    f = $fopen("file_output_and_string_formatting_fopen_a_appends.txt", "a");
    $fwrite(f, "one,");
    $fclose(f);
    f = $fopen("file_output_and_string_formatting_fopen_a_appends.txt", "a");
    $fwrite(f, "two");
    $fclose(f);
    show("file_output_and_string_formatting_fopen_a_appends.txt");
    // Leave the file empty, so that a second run in the same directory prints the same.
    f = $fopen("file_output_and_string_formatting_fopen_a_appends.txt", "w");
    $fclose(f);
  end
endmodule
